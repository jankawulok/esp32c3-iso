#include "c3_radio_group.h"
#include <assert.h>
int main(void)
{
    c3_radio_jobs_t pool={0}; c3_radio_group_t group={0};
    c3_radio_job_spec_t specs[4];
    for(unsigned i=0;i<4;++i) specs[i]=(c3_radio_job_spec_t){
        .coarse=100+3*i,.fine=0,.bis_counter=65535,.activity=i+1,.subevent=i,.channel=30+i};
    assert(c3_radio_jobs_prepare_set(&pool,specs,4));
    assert(c3_radio_group_begin(&group,&pool));
    assert(c3_radio_group_acquire(&group,true));
    uint32_t stale=pool.jobs[3].token;
    for(unsigned i=0;i<4;++i) {
        uint8_t image[C3_RADIO_PROGRAM_BYTES];
        assert(c3_radio_jobs_program_image(&pool,pool.jobs[i].token,0x40380000,1560,5,image));
        assert(image[24]==i+1);
        assert(c3_radio_jobs_publication_begin(&pool,pool.jobs[i].token));
        assert(c3_radio_jobs_publication_confirm(&pool,pool.jobs[i].token,
            (c3_radio_queue_snapshot_t){(14+i)&15,i},
            (c3_radio_queue_snapshot_t){(15+i)&15,i+1}));
    }
    const unsigned order[]={2,0,1,3};
    for(unsigned k=0;k<4;++k) {
        unsigned i=order[k]; uint32_t token=pool.jobs[i].token;
        c3_radio_job_action_t action;
        assert(c3_radio_jobs_frame(&pool,token,0,&action));
        assert(c3_radio_group_eof(&group,&pool,token,0));
        assert(!c3_radio_group_can_release(&group,&pool));
        assert(c3_radio_group_retire(&group,&pool,token,true));
        assert(c3_radio_group_can_release(&group,&pool)==(k==3));
    }
    assert(group.retired_mask==15 && group.eof_mask==15);
    assert(c3_radio_group_released(&group,&pool,true));
    assert(c3_radio_jobs_prepare_set(&pool,specs,4));
    c3_radio_job_action_t action;
    assert(!c3_radio_jobs_frame(&pool,stale,2,&action));
    return 0;
}
