#include "c3_radio_group.h"
#include <assert.h>
#include <string.h>
#include <stdio.h>
static void prepare(c3_radio_jobs_t *pool,c3_radio_group_t *group)
{
    c3_radio_job_spec_t first={.coarse=0x0ffffffeu,.fine=600,.bis_counter=65535,
        .activity=1,.subevent=0,.channel=31};
    uint8_t channels[3]={31,32,36},images[3][C3_RADIO_PROGRAM_BYTES];
    memset(images,0xa5,sizeof(images));
    c3_radio_jobs_t before=*pool;
    uint8_t previous[sizeof(images)];memcpy(previous,images,sizeof(images));
    /* Current 1200us windows cannot fit adjacent 814us opportunities. */
    assert(!c3_radio_jobs_prepare_triple(pool,&first,1628,channels,0x40380000,2400,5,images));
    assert(!memcmp(pool,&before,sizeof(before)) && !memcmp(images,previous,sizeof(images)));
    assert(c3_radio_jobs_prepare_triple(pool,&first,1628,channels,0x40380000,1528,5,images));
    assert(pool->active_count==3 && pool->jobs[2].spec.coarse==4 && pool->jobs[2].spec.fine==106);
    for (unsigned i=0;i<3u;++i) {
        assert((pool->jobs[i].token&3u)==i);
        assert(pool->jobs[i].spec.subevent==i && images[i][24]==i+1);
    }
    assert(c3_radio_group_begin(group,pool) && group->count==3);
    assert(c3_radio_group_acquire(group,true));
}
static void publish(c3_radio_jobs_t *pool,unsigned i)
{
    uint32_t token=pool->jobs[i].token;
    assert(c3_radio_jobs_publication_begin(pool,token));
    assert(c3_radio_jobs_publication_confirm(pool,token,
        (c3_radio_queue_snapshot_t){(15+i)&15u,i},
        (c3_radio_queue_snapshot_t){i,i+1}));
}
static void finish(c3_radio_jobs_t *pool,c3_radio_group_t *group,unsigned i)
{
    uint32_t token=pool->jobs[i].token;c3_radio_job_action_t action;
    assert(c3_radio_jobs_frame(pool,token,0,&action));
    assert(c3_radio_group_eof(group,pool,token,0));
    assert(!c3_radio_group_can_release(group,pool));
    assert(c3_radio_group_retire(group,pool,token,true));
}
int main(void)
{
    c3_radio_jobs_t pool={0};c3_radio_group_t group={0};c3_radio_job_action_t action;
    prepare(&pool,&group);
    for (unsigned i=0;i<3u;++i) publish(&pool,i);
    uint32_t stale=pool.jobs[1].token;
    assert(!c3_radio_jobs_frame(&pool,(stale&~3u)|3u,2,&action));
    /* Out-of-order completion must not release while middle still owns RX. */
    finish(&pool,&group,2);finish(&pool,&group,0);
    uint32_t middle=pool.jobs[1].token;
    assert(!c3_radio_group_can_release(&group,&pool));
    assert(c3_radio_jobs_rx_claim(&pool,middle,9,2));
    assert(!c3_radio_jobs_rx_retired(&pool,middle,1));
    assert(c3_radio_jobs_rx_retired(&pool,middle,0));
    finish(&pool,&group,1);
    assert(group.eof_mask==7 && group.retired_mask==7);
    assert(c3_radio_group_can_release(&group,&pool));
    assert(c3_radio_group_released(&group,&pool,true));
    prepare(&pool,&group);
    for (unsigned i=0;i<3u;++i) publish(&pool,i);
    assert(!c3_radio_jobs_frame(&pool,stale,2,&action));
    finish(&pool,&group,0);finish(&pool,&group,1);finish(&pool,&group,2);
    assert(c3_radio_group_released(&group,&pool,true));
    /* Pair preparation after triple retirement clears the unused third slot. */
    c3_radio_job_spec_t pair[2]={pool.jobs[0].spec,pool.jobs[2].spec};
    pair[1].activity=2;
    assert(c3_radio_jobs_prepare(&pool,pair));
    assert(pool.active_count==2 && !pool.jobs[2].token && pool.jobs[2].state==C3_RADIO_JOB_FREE);
    pool=(c3_radio_jobs_t){0};group=(c3_radio_group_t){0};prepare(&pool,&group);
    publish(&pool,0);publish(&pool,1);
    uint32_t last=pool.jobs[2].token;
    assert(c3_radio_jobs_publication_begin(&pool,last));
    assert(!c3_radio_jobs_publication_confirm(&pool,last,
        (c3_radio_queue_snapshot_t){1,2},(c3_radio_queue_snapshot_t){1,2}));
    finish(&pool,&group,0);finish(&pool,&group,1);
    assert(pool.jobs[2].native_pending && group.reservation_owned);
    assert(!c3_radio_group_can_release(&group,&pool) && !c3_radio_jobs_reusable(&pool));
    assert(!c3_radio_jobs_discard_prepared(&pool,last));
    /* Missing middle retirement remains fail closed. */
    pool=(c3_radio_jobs_t){0};group=(c3_radio_group_t){0};prepare(&pool,&group);
    for (unsigned i=0;i<3u;++i) publish(&pool,i);
    finish(&pool,&group,0);finish(&pool,&group,2);
    middle=pool.jobs[1].token;
    assert(c3_radio_jobs_frame(&pool,middle,0,&action));
    assert(c3_radio_group_eof(&group,&pool,middle,0));
    assert(!c3_radio_group_retire(&group,&pool,middle,false));
    assert(group.blocked && group.reservation_owned && pool.jobs[1].native_pending);
    puts("three-job preparation, ownership and fault tests passed");
    return 0;
}
