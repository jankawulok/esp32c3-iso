#include "c3_sched_events.h"
#include <assert.h>
#include <string.h>
#include <stdio.h>
int main(void)
{
 c3_sched_events_t r,before;c3_sched_key_t k[8],out={9,9};
 c3_iso_sched_request_t q={.start_hus=10000,.duration_hus=1000};
 assert(c3_sched_events_init(&r,1));
 for(unsigned i=0;i<8;i++)assert(c3_sched_events_add(&r,(c3_sched_family_t)(i+1),i+1,&q,&k[i]));
 before=r;assert(!c3_sched_events_add(&r,C3_SCHED_CIS,99,&q,&out));
 assert(out.generation==9 && out.id==9 && !memcmp(&r,&before,sizeof r));
 assert(c3_sched_events_acquire(&r,k[0],C3_SCHED_OWNER_ALL));
 assert(!c3_sched_events_retire(&r,k[0]));
 assert(c3_sched_events_release(&r,k[0],C3_SCHED_OWNER_ARBITER));
 assert(!c3_sched_events_retire(&r,k[0]));
 assert(c3_sched_events_release(&r,k[0],C3_SCHED_OWNER_PROGRAMMER));
 assert(!c3_sched_events_retire(&r,k[0]));
 assert(c3_sched_events_release(&r,k[0],C3_SCHED_OWNER_CALLBACK));
 assert(c3_sched_events_retire(&r,k[0]));
 assert(!c3_sched_events_release(&r,k[0],1));
 assert(c3_sched_events_add(&r,C3_SCHED_CIS,1,&q,&out));
 assert(out.id!=k[0].id);assert(!c3_sched_events_acquire(&r,k[0],1));
 assert(c3_sched_events_retire(&r,out));
 for(unsigned i=1;i<8;i++)assert(c3_sched_events_retire(&r,k[i]));
 assert(c3_sched_events_next_generation(&r,2));
 assert(c3_sched_events_add(&r,C3_SCHED_TEST,1,&q,&out));
 assert(!c3_sched_events_acquire(&r,k[0],1));
 assert(c3_sched_events_acquire(&r,out,3));
 assert(c3_sched_events_uncertain(&r,out));
 assert(c3_sched_events_release(&r,out,3));
 assert(!c3_sched_events_retire(&r,out));
 assert(!c3_sched_events_next_generation(&r,3));
 c3_sched_events_t privacy;
 assert(c3_sched_events_init(&privacy,1));
 assert(c3_sched_events_add(&privacy,C3_SCHED_PRIVACY,123,&q,&out));
 assert(privacy.events[0].family==C3_SCHED_PRIVACY);
 puts("scheduler event registry: PASS (capacity, stale identity, independent owners, uncertainty)");
}
