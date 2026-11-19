#include "c3_sched_timer_readback.h"
#include <assert.h>
#include <string.h>
#include <stdio.h>
int main(void)
{
 c3_sched_timer_readback_t r={.complete=true,.stable=true,.control=0x1800};
 for(unsigned fine=0;fine<625;fine++)for(unsigned wrap=0;wrap<2;wrap++) {
  uint32_t c=wrap?0x0fffffffu:0;
  r.sleep_coarse=c;r.coarse=c;r.fine_raw=624-fine;
  assert(c3_sched_timer_readback_matches(&r,(c3_iso_timer_target_t){c,fine}));
  r.fine_raw^=1;assert(!c3_sched_timer_readback_matches(&r,(c3_iso_timer_target_t){c,fine}));r.fine_raw^=1;
 }
 c3_iso_timer_target_t off={UINT32_MAX,0};r.control=0x1000;r.sleep_coarse=UINT32_MAX;
 r.coarse=123;r.fine_raw=0xffffffff;assert(c3_sched_timer_readback_matches(&r,off));
 c3_sched_timer_owner_t s,before; c3_sched_timer_ticket_t t={0},saved=t;
 c3_sched_timer_quiescence_t q={.epoch=1,.complete=true,.serialized=true,.producer_frozen=true,
 .irq_quiescent=true,.callbacks_quiescent=true,.programmer_empty=true,.calendar_empty=true};
 assert(c3_sched_timer_owner_init(&s,1,C3_TIMER_NATIVE));before=s;
 r.sleep_coarse=123;
 assert(!c3_sched_timer_transfer_begin_readback(&s,C3_TIMER_COMPONENT,&q,&r,&t));
 assert(!memcmp(&s,&before,sizeof s)&&!memcmp(&t,&saved,sizeof t));
 r.sleep_coarse=UINT32_MAX;r.control|=0x800;
 assert(!c3_sched_timer_transfer_begin_readback(&s,C3_TIMER_COMPONENT,&q,&r,&t));r.control&=~0x800u;
 r.stable=false;assert(!c3_sched_timer_transfer_begin_readback(&s,C3_TIMER_COMPONENT,&q,&r,&t));r.stable=true;
 assert(c3_sched_timer_transfer_begin_readback(&s,C3_TIMER_COMPONENT,&q,&r,&t));before=s;
 r.control|=0x800;q.timer_disabled=true;q.sleep_mirror_disabled=true;
 assert(!c3_sched_timer_transfer_complete_readback(&s,t,&q,&r,true));
 assert(!memcmp(&s,&before,sizeof s));r.control&=~0x800u;
 assert(!c3_sched_timer_transfer_complete_readback(&s,t,&q,&r,false));
 q.irq_quiescent=false;assert(!c3_sched_timer_transfer_complete_readback(&s,t,&q,&r,true));q.irq_quiescent=true;
 assert(c3_sched_timer_transfer_complete_readback(&s,t,&q,&r,true));
 assert(c3_sched_timer_owner_matches(&s,2,C3_TIMER_COMPONENT));
 assert(!c3_sched_timer_readback_matches(&r,(c3_iso_timer_target_t){UINT32_MAX,1}));
 r.complete=false;assert(!c3_sched_timer_readback_matches(&r,off));
 r=(c3_sched_timer_readback_t){.complete=true,.coarse=123,.fine_raw=4};
 c3_sched_timer_readback_t second=r,out={0},saved_out=out;
 uint32_t *fields[]={&second.sleep_coarse,&second.control,&second.coarse,&second.fine_raw};
 for(unsigned i=0;i<4;i++) {
  *fields[i]^=1;assert(!c3_sched_timer_readback_pair(&r,&second,&out));
  assert(!memcmp(&out,&saved_out,sizeof out));*fields[i]^=1;
 }
 assert(!c3_sched_timer_readback_pair(&r,&second,&r));
 assert(c3_sched_timer_readback_pair(&r,&second,&out)&&out.stable);
 second.complete=false;assert(!c3_sched_timer_readback_pair(&r,&second,&out));
 puts("timer readback: PASS (1250 fine/wrap targets, disable/mirror coupling, handover refusal retention)");
}
