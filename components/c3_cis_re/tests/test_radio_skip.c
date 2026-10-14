#include "c3_radio_group.h"
#include <assert.h>
#include <stdio.h>
int main(void){
 c3_radio_jobs_t p={0};c3_radio_group_t g={0};c3_radio_job_action_t a;
 c3_radio_job_spec_t s[2]={{.activity=1,.subevent=0},{.activity=2,.subevent=1}};
 assert(c3_radio_jobs_prepare_adjacent(&p,s));assert(c3_radio_group_begin_adjacent(&g,&p));
 assert(c3_radio_group_acquire(&g,true));
 uint32_t first=p.jobs[0].token,tail=p.jobs[1].token;
 assert(c3_radio_jobs_queued(&p,first));assert(c3_radio_jobs_queued(&p,tail));
 assert(!c3_radio_group_skipped(&g,&p,tail,4));
 assert(c3_radio_jobs_frame(&p,tail,4,&a));
 assert(!c3_radio_group_skipped(&g,&p,tail,0));
 assert(c3_radio_group_skipped(&g,&p,tail,4));assert(p.jobs[1].native_pending);
 assert(!c3_radio_group_can_release(&g,&p));
 assert(c3_radio_group_retire(&g,&p,tail,true));assert(!c3_radio_group_can_release(&g,&p));
 assert(c3_radio_jobs_frame(&p,first,0,&a));assert(c3_radio_group_eof(&g,&p,first,0));
 assert(!c3_radio_group_can_release(&g,&p));
 assert(c3_radio_group_retire(&g,&p,first,true));assert(c3_radio_group_can_release(&g,&p));
 assert(c3_radio_group_released(&g,&p,true));
 puts("Observed skip cannot release until both native receipts: PASS");
}
