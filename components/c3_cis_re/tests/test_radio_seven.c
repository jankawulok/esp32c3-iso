#include "c3_radio_jobs.h"
#include "c3_radio_group.h"
#include <assert.h>
#include <stdio.h>
#include <string.h>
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
    /* Mapped records leave record1 to a hypothetical ACL owner. This is only
     * the component model; the test never allocates controller activity IDs. */
    c3_radio_jobs_t mapped={0},before=mapped;
    c3_radio_group_t mapped_group={0};
    const uint8_t expected_ids[7]={2,3,8,4,5,6,7};
    for(unsigned j=0;j<7;j++)assert(c3_radio_jobs_dual_activity(3,j)==(j==0?1:j+2));
    assert(!c3_radio_jobs_dual_activity(0,0) && !c3_radio_jobs_dual_activity(4,0));
    assert(!c3_radio_jobs_dual_activity(2,7));
    for(unsigned i=0;i<7;i++) {
        assert(c3_radio_jobs_dual_activity(1,i)==i+1u);
        specs[i].activity=c3_radio_jobs_dual_activity(2,i);
        assert(specs[i].activity==expected_ids[i]);
    }
    assert(!c3_radio_jobs_prepare_set(&mapped,specs,7));
    assert(!memcmp(&mapped,&before,sizeof mapped));
    assert(!c3_radio_jobs_prepare_mapped(&mapped,specs,7,0xfeu));
    assert(!memcmp(&mapped,&before,sizeof mapped));
    assert(c3_radio_jobs_prepare_mapped(&mapped,specs,7,0x1fcu));
    assert(c3_radio_group_begin(&mapped_group,&mapped));
    assert(c3_radio_group_acquire(&mapped_group,true));
    for(unsigned i=0;i<7;i++) {
        uint32_t token=mapped.jobs[i].token;
        uint8_t image[C3_RADIO_PROGRAM_BYTES];
        assert(c3_radio_jobs_program_image(&mapped,token,0x40380000,750,5,image));
        assert(image[24]==expected_ids[i]);
        assert(c3_radio_jobs_queued(&mapped,token));
        assert(!c3_radio_jobs_rx_claim(&mapped,token,1,1));
        assert(c3_radio_jobs_rx_claim(&mapped,token,1,expected_ids[i]));
        assert(c3_radio_jobs_frame(&mapped,token,0,&action));
        assert(action.activity==expected_ids[i]);
        assert(!c3_radio_jobs_released(&mapped,token,true));
        assert(!c3_radio_jobs_rx_retired(&mapped,token,1));
        assert(c3_radio_jobs_rx_retired(&mapped,token,2));
        assert(c3_radio_group_eof(&mapped_group,&mapped,token,0));
        assert(c3_radio_group_retire(&mapped_group,&mapped,token,true));
    }
    assert(c3_radio_group_can_release(&mapped_group,&mapped));
    assert(c3_radio_group_released(&mapped_group,&mapped,true));
    before=mapped;
    assert(!c3_radio_jobs_prepare_mapped(&mapped,specs,7,0x1fdu)); /* reserved0 */
    assert(!c3_radio_jobs_prepare_mapped(&mapped,specs,7,0x5fcu)); /* outside bound */
    specs[6].activity=specs[0].activity;
    assert(!c3_radio_jobs_prepare_mapped(&mapped,specs,7,0x1fcu));
    specs[6].activity=255u;
    assert(!c3_radio_jobs_prepare_mapped(&mapped,specs,7,0x1fcu));
    assert(!memcmp(&mapped,&before,sizeof mapped));
    /* Sparse publication: omit only never-published third copies, retain
     * both BIS first/middle jobs and BIG control, then release all generations. */
    mapped=(c3_radio_jobs_t){0};mapped_group=(c3_radio_group_t){0};
    specs[6].activity=expected_ids[6];
    assert(c3_radio_jobs_prepare_mapped(&mapped,specs,7,0x1fcu));
    assert(c3_radio_group_begin(&mapped_group,&mapped));
    assert(c3_radio_group_acquire(&mapped_group,true));
    for(unsigned i=0;i<7u;i++) {
        uint32_t t=mapped.jobs[i].token;
        if(i==2u || i==5u) {
            assert(c3_radio_group_cancel_unpublished(&mapped_group,&mapped,t,true));
            assert(!c3_radio_jobs_frame(&mapped,t,0u,&action));
        } else {
            assert(c3_radio_jobs_publication_begin(&mapped,t));
            assert(c3_radio_jobs_publication_confirm(&mapped,t,
                (c3_radio_queue_snapshot_t){15u,0u},(c3_radio_queue_snapshot_t){0u,1u}));
            assert(!c3_radio_group_cancel_unpublished(&mapped_group,&mapped,t,true));
            assert(c3_radio_jobs_frame(&mapped,t,0u,&action));
            assert(c3_radio_group_eof(&mapped_group,&mapped,t,0u));
            assert(c3_radio_group_retire(&mapped_group,&mapped,t,true));
        }
        assert(c3_radio_group_can_release(&mapped_group,&mapped)==(i==6u));
    }
    assert(mapped_group.eof_mask==127u && mapped_group.retired_mask==127u);
    assert(c3_radio_group_released(&mapped_group,&mapped,true));
    /* Accepted-copy cancellation candidates retain exact BIS/payload identity. */
    mapped=(c3_radio_jobs_t){0};mapped_group=(c3_radio_group_t){0};
    for(unsigned i=0;i<7u;i++) {
        specs[i].payload_count=0x123456789u;specs[i].bis_counter=0x6789u;
        specs[i].payload_count_valid=true;
    }
    assert(c3_radio_jobs_prepare_mapped(&mapped,specs,7,0x1fcu));
    assert(c3_radio_group_begin(&mapped_group,&mapped));
    assert(c3_radio_group_acquire(&mapped_group,true));
    uint32_t accepted=mapped.jobs[0].token;
    assert(!c3_radio_group_cancel_candidates(&mapped_group,&mapped,accepted));
    assert(c3_radio_jobs_queued(&mapped,accepted));
    assert(c3_radio_group_cancel_candidates(&mapped_group,&mapped,accepted)==6u);
    assert(!c3_radio_group_cancel_candidates(&mapped_group,&mapped,accepted+16u));
    assert(c3_radio_jobs_publication_begin(&mapped,mapped.jobs[1].token));
    assert(c3_radio_group_cancel_candidates(&mapped_group,&mapped,accepted)==4u);
    c3_radio_jobs_t cancel_saved=mapped;
    mapped.jobs[2].spec.payload_count++;
    assert(!c3_radio_group_cancel_candidates(&mapped_group,&mapped,accepted));mapped=cancel_saved;
    mapped.jobs[2].spec.bis_counter++;
    assert(!c3_radio_group_cancel_candidates(&mapped_group,&mapped,accepted));mapped=cancel_saved;
    mapped.jobs[2].spec.bis_index=2u;
    assert(!c3_radio_group_cancel_candidates(&mapped_group,&mapped,accepted));mapped=cancel_saved;
    mapped.jobs[2].native_pending=true;
    assert(!c3_radio_group_cancel_candidates(&mapped_group,&mapped,accepted));mapped=cancel_saved;
    mapped_group.blocked=true;
    assert(!c3_radio_group_cancel_candidates(&mapped_group,&mapped,accepted));mapped_group.blocked=false;
    mapped.jobs[0].spec.payload_count_valid=false;
    assert(!c3_radio_group_cancel_candidates(&mapped_group,&mapped,accepted));mapped=cancel_saved;
    assert(c3_radio_jobs_queued(&mapped,mapped.jobs[6].token));
    assert(!c3_radio_group_cancel_candidates(&mapped_group,&mapped,mapped.jobs[6].token));
    assert(c3_radio_jobs_queued(&mapped,mapped.jobs[3].token));
    assert(c3_radio_group_cancel_candidates(&mapped_group,&mapped,mapped.jobs[3].token)==0x30u);
    puts("radio_seven: PASS");
}
