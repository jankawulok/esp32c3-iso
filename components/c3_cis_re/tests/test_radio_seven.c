#include "c3_radio_jobs.h"
#include "c3_radio_group.h"
#include <assert.h>
#include <stdio.h>
int main(void)
{
    _Static_assert(C3_RADIO_JOB_CAPACITY==8u,"recovery test needs eight component slots");
    c3_radio_jobs_t pool={0};c3_radio_group_t group={0};c3_radio_job_spec_t specs[7];
    for(unsigned i=0;i<7;i++)specs[i]=(c3_radio_job_spec_t){.coarse=100+i*4,.fine=10,
        .activity=(uint8_t)(i+1),.subevent=(uint8_t)i,.bis_counter=9,.channel=(uint8_t)i,
        .bis_index=i<6?(uint8_t)(i/3+1):0,.copy_index=i<6?(uint8_t)(i%3):0};
    assert(c3_radio_jobs_prepare_set(&pool,specs,7));assert(c3_radio_group_begin(&group,&pool));
    assert(c3_radio_group_acquire(&group,true));
    uint32_t old=pool.jobs[6].token;
    for(unsigned i=0;i<7;i++) {
        uint32_t token=pool.jobs[i].token;assert((token&C3_RADIO_TOKEN_MASK)==i);
        uint8_t image[C3_RADIO_PROGRAM_BYTES];assert(c3_radio_jobs_program_image(&pool,token,0x40380000,750,5,image));
        assert(image[24]==i+1);assert(c3_radio_jobs_queued(&pool,token));
        c3_radio_job_action_t action;assert(c3_radio_jobs_frame(&pool,token,0,&action));
        assert(action.activity==i+1 && action.bis_index==specs[i].bis_index);
        assert(c3_radio_group_eof(&group,&pool,token,0));assert(c3_radio_group_retire(&group,&pool,token,true));
    }
    assert(group.eof_mask==127 && group.retired_mask==127);
    assert(c3_radio_group_can_release(&group,&pool));assert(c3_radio_group_released(&group,&pool,true));
    assert(c3_radio_jobs_prepare_set(&pool,specs,7));c3_radio_job_action_t action;
    assert(!c3_radio_jobs_frame(&pool,old,0,&action));
    puts("radio_seven: PASS");
}
