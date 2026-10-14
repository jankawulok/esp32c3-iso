#include "c3_radio_jobs.h"
#include "c3_radio_group.h"
#include <assert.h>
#include <stdio.h>
int main(void)
{
 c3_radio_jobs_t pool={0};
 c3_radio_job_spec_t specs[2]={{.coarse=10,.fine=100,.activity=1,.channel=3,.subevent=0},
                              {.coarse=12,.fine=478,.activity=2,.channel=7,.subevent=1}};
 assert(!c3_radio_jobs_prepare(&pool,specs));
 assert(pool.generation==0);
 assert(c3_radio_jobs_prepare_adjacent(&pool,specs));
 assert(pool.active_count==2 && pool.jobs[1].spec.subevent==1);
 c3_radio_group_t group={0};
 assert(!c3_radio_group_begin(&group,&pool));
 assert(!group.prepared);
 assert(c3_radio_group_begin_adjacent(&group,&pool));
 assert(c3_radio_group_acquire(&group,true));
 assert(!c3_radio_group_can_release(&group,&pool));
 assert(!c3_radio_jobs_prepare_adjacent(&pool,specs));
 c3_radio_jobs_t other={0}; specs[1].subevent=2;
 assert(!c3_radio_jobs_prepare_adjacent(&other,specs));
 assert(other.generation==0);
 assert(c3_radio_jobs_prepare(&other,specs));
 puts("adjacent/legacy validation PASS");
}
