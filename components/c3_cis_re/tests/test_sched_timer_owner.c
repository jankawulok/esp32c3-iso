#include "c3_sched_timer_owner.h"
#include <assert.h>
#include <stdio.h>
#include <string.h>
#include <stddef.h>
int main(void)
{
 c3_sched_timer_owner_t s,before;c3_sched_timer_ticket_t t,stale;
 c3_sched_timer_quiescence_t q={.epoch=1,.complete=true,.serialized=true,.producer_frozen=true,
 .timer_disabled=true,.sleep_mirror_disabled=true,.irq_quiescent=true,.callbacks_quiescent=true,
 .programmer_empty=true,.calendar_empty=true};
 assert(c3_sched_timer_owner_init(&s,1,C3_TIMER_NATIVE));
 const size_t gates[]={offsetof(c3_sched_timer_quiescence_t,complete),offsetof(c3_sched_timer_quiescence_t,serialized),
 offsetof(c3_sched_timer_quiescence_t,producer_frozen),offsetof(c3_sched_timer_quiescence_t,timer_disabled),
 offsetof(c3_sched_timer_quiescence_t,sleep_mirror_disabled),offsetof(c3_sched_timer_quiescence_t,irq_quiescent),
 offsetof(c3_sched_timer_quiescence_t,callbacks_quiescent),offsetof(c3_sched_timer_quiescence_t,programmer_empty),
 offsetof(c3_sched_timer_quiescence_t,calendar_empty)};
 for(unsigned i=0;i<sizeof gates/sizeof gates[0];i++) {
  c3_sched_timer_quiescence_t bad=q;bool value=false;memcpy((char *)&bad+gates[i],&value,sizeof value);
  before=s;assert(!c3_sched_timer_transfer_begin(&s,C3_TIMER_COMPONENT,&bad,&t));assert(!memcmp(&s,&before,sizeof s));
 }

 before=s;q.sleep_mirror_disabled=false;
 assert(!c3_sched_timer_transfer_begin(&s,C3_TIMER_COMPONENT,&q,&t));assert(!memcmp(&s,&before,sizeof s));
 q.sleep_mirror_disabled=true;assert(c3_sched_timer_transfer_begin(&s,C3_TIMER_COMPONENT,&q,&t));stale=t;
 assert(!c3_sched_timer_owner_matches(&s,1,C3_TIMER_NATIVE));
 assert(!c3_sched_timer_owner_matches(&s,1,C3_TIMER_COMPONENT));
 before=s;assert(!c3_sched_timer_transfer_complete(&s,t,&q,false));assert(!memcmp(&s,&before,sizeof s));
 assert(c3_sched_timer_transfer_complete(&s,t,&q,true));
 assert(c3_sched_timer_owner_matches(&s,2,C3_TIMER_COMPONENT));assert(!c3_sched_timer_transfer_complete(&s,t,&q,true));
 q.epoch=2;assert(c3_sched_timer_transfer_begin(&s,C3_TIMER_NATIVE,&q,&t));
 assert(!c3_sched_timer_transfer_unknown(&s,stale));assert(c3_sched_timer_transfer_unknown(&s,t));
 assert(!c3_sched_timer_transfer_complete(&s,t,&q,true));
 assert(!c3_sched_timer_owner_matches(&s,2,C3_TIMER_COMPONENT));
 c3_sched_timer_owner_t hs,hus;
 c3_sched_timer_quiescence_t proof[2]={q,q};
 c3_sched_timer_ticket_t pair[2]={0};
 assert(c3_sched_timer_owner_init(&hs,2,C3_TIMER_NATIVE));
 assert(c3_sched_timer_owner_init(&hus,3,C3_TIMER_NATIVE));
 assert(!c3_sched_timer_pair_begin(&hs,&hus,C3_TIMER_COMPONENT,proof,pair));
 assert(c3_sched_timer_owner_matches(&hs,2,C3_TIMER_NATIVE));
 assert(c3_sched_timer_owner_matches(&hus,3,C3_TIMER_NATIVE));
 assert(!pair[0].ticket&&!pair[1].ticket);
 proof[1].epoch=3;
 assert(c3_sched_timer_pair_begin(&hs,&hus,C3_TIMER_COMPONENT,proof,pair));
 proof[1].callbacks_quiescent=false;
 assert(!c3_sched_timer_pair_complete(&hs,&hus,pair,proof,true));
 assert(hs.transferring&&hus.transferring&&hs.epoch==2&&hus.epoch==3);
 proof[1].callbacks_quiescent=true;
 assert(!c3_sched_timer_pair_complete(&hs,&hus,pair,proof,false));
 assert(c3_sched_timer_pair_complete(&hs,&hus,pair,proof,true));
 assert(c3_sched_timer_owner_matches(&hs,3,C3_TIMER_COMPONENT));
 assert(c3_sched_timer_owner_matches(&hus,4,C3_TIMER_COMPONENT));
 assert(!c3_sched_timer_pair_complete(&hs,&hus,pair,proof,true));
 puts("timer ownership: PASS (sleep mirror, stale epoch/tickets, transition exclusion, unknown retention)");
}
