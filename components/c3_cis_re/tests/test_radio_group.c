#include "c3_radio_group.h"
#include <assert.h>
#include <stdio.h>
#include <string.h>

static void prepare(c3_radio_jobs_t *pool, c3_radio_group_t *group)
{
    c3_radio_job_spec_t specs[2] = {
        {.coarse=100,.fine=10,.bis_counter=7,.activity=1,.subevent=0,.channel=3},
        {.coarse=105,.fine=141,.bis_counter=7,.activity=2,.subevent=2,.channel=9}
    };
    assert(c3_radio_jobs_prepare(pool, specs));
    assert(c3_radio_group_begin(group, pool));
    assert(!c3_radio_group_acquire(group, false));
    assert(c3_radio_group_acquire(group, true));
}

static void publish(c3_radio_jobs_t *pool, unsigned index, uint8_t producer)
{
    uint32_t token = pool->jobs[index].token;
    assert(c3_radio_jobs_publication_begin(pool, token));
    assert(c3_radio_jobs_publication_confirm(pool, token,
        (c3_radio_queue_snapshot_t){producer,index},
        (c3_radio_queue_snapshot_t){(producer+1u)&15u,index+1u}));
}

static void finish(c3_radio_jobs_t *pool, c3_radio_group_t *group, unsigned index)
{
    c3_radio_job_action_t action;
    uint32_t token = pool->jobs[index].token;
    assert(c3_radio_jobs_frame(pool, token, 0u, &action));
    assert(c3_radio_group_eof(group, pool, token, 0u));
    assert(!c3_radio_group_can_release(group, pool));
    assert(c3_radio_group_retire(group, pool, token, true));
}

int main(void)
{
    c3_radio_jobs_t pool = {0};
    c3_radio_group_t group = {0};
    prepare(&pool, &group);
    publish(&pool, 0u, 15u); publish(&pool, 1u, 0u);
    finish(&pool, &group, 0u);
    assert(!c3_radio_group_can_release(&group, &pool));
    assert(group.reservation_owned && pool.jobs[1].native_pending);
    assert(!c3_radio_group_released(&group, &pool, true));
    assert(!c3_radio_group_retire(&group, &pool, pool.jobs[0].token, true));
    finish(&pool, &group, 1u);
    assert(c3_radio_group_can_release(&group, &pool));
    assert(c3_radio_group_released(&group, &pool, true));
    assert(c3_radio_group_stop_retired(&group,&pool,true,true));
    assert(!c3_radio_group_stop_retired(&group,&pool,false,true));
    assert(!c3_radio_group_stop_retired(&group,&pool,true,false));
    c3_radio_group_t saved_group=group;
    c3_radio_jobs_t saved_pool=pool;
    group.prepared=true;assert(!c3_radio_group_stop_retired(&group,&pool,true,true));group=saved_group;
    group.reservation_owned=true;assert(!c3_radio_group_stop_retired(&group,&pool,true,true));group=saved_group;
    group.blocked=true;assert(!c3_radio_group_stop_retired(&group,&pool,true,true));group=saved_group;
    group.retired_mask=1;assert(!c3_radio_group_stop_retired(&group,&pool,true,true));group=saved_group;
    group.eof_mask=1;assert(!c3_radio_group_stop_retired(&group,&pool,true,true));group=saved_group;
    group.token[0]++;assert(!c3_radio_group_stop_retired(&group,&pool,true,true));group=saved_group;
    pool.jobs[0].native_pending=true;assert(!c3_radio_group_stop_retired(&group,&pool,true,true));pool=saved_pool;
    pool.rx_owner_token=pool.jobs[0].token;assert(!c3_radio_group_stop_retired(&group,&pool,true,true));pool=saved_pool;
    assert(!c3_radio_group_stop_retired(NULL,&pool,true,true));
    assert(!c3_radio_group_stop_retired(&group,NULL,true,true));
    uint32_t stale = group.token[0];
    prepare(&pool, &group);
    assert(!c3_radio_group_eof(&group, &pool, stale, 0u));
    publish(&pool, 0u, 1u); publish(&pool, 1u, 2u);
    finish(&pool, &group, 1u); /* Reversed reports must still retain first. */
    finish(&pool, &group, 0u);
    assert(!c3_radio_group_released(&group, &pool, false));
    assert(group.blocked && group.reservation_owned);

    pool = (c3_radio_jobs_t){0}; group = (c3_radio_group_t){0};
    prepare(&pool, &group); publish(&pool, 0u, 3u);
    assert(c3_radio_jobs_publication_begin(&pool, pool.jobs[1].token));
    assert(!c3_radio_jobs_publication_confirm(&pool, pool.jobs[1].token,
        (c3_radio_queue_snapshot_t){4,1}, (c3_radio_queue_snapshot_t){4,1}));
    finish(&pool, &group, 0u);
    assert(!c3_radio_group_can_release(&group, &pool));
    assert(pool.jobs[1].native_pending && group.reservation_owned);

    pool = (c3_radio_jobs_t){0}; group = (c3_radio_group_t){0};
    prepare(&pool, &group); publish(&pool, 0u, 5u); publish(&pool, 1u, 6u);
    c3_radio_job_action_t action;
    uint32_t token = pool.jobs[0].token;
    assert(c3_radio_jobs_rx_claim(&pool, token, 9u, 1u));
    assert(c3_radio_jobs_frame(&pool, token, 0u, &action));
    assert(!c3_radio_group_eof(&group, &pool, token, 0u));
    assert(group.blocked && pool.rx_owner_token == token);
    assert(!c3_radio_group_can_release(&group, &pool));
    pool = (c3_radio_jobs_t){0}; group = (c3_radio_group_t){0};
    prepare(&pool, &group); publish(&pool, 0u, 7u); publish(&pool, 1u, 8u);
    token = pool.jobs[0].token;
    assert(c3_radio_jobs_frame(&pool, token, 4u, &action));
    assert(!c3_radio_group_eof(&group, &pool, token, 4u));
    assert(group.blocked && pool.jobs[0].native_pending && group.reservation_owned);

    pool = (c3_radio_jobs_t){0}; group = (c3_radio_group_t){0};
    prepare(&pool, &group); publish(&pool, 0u, 9u); publish(&pool, 1u, 10u);
    token = pool.jobs[0].token;
    assert(c3_radio_jobs_frame(&pool, token, 0u, &action));
    assert(c3_radio_group_eof(&group, &pool, token, 0u));
    assert(!c3_radio_group_retire(&group, &pool, token, false));
    assert(group.blocked && pool.jobs[0].native_pending && group.reservation_owned);
    /* Never-published cancellation must coexist with real queue retirement. */
    pool=(c3_radio_jobs_t){0};group=(c3_radio_group_t){0};
    prepare(&pool,&group);token=pool.jobs[1].token;
    c3_radio_jobs_t before_pool=pool;c3_radio_group_t before_group=group;
    assert(!c3_radio_group_cancel_unpublished(&group,&pool,token,false));
    assert(!c3_radio_group_cancel_unpublished(&group,&pool,token+16u,true));
    assert(!memcmp(&pool,&before_pool,sizeof pool) && !memcmp(&group,&before_group,sizeof group));
    pool.rx_owner_token=token;
    assert(!c3_radio_group_cancel_unpublished(&group,&pool,token,true));pool=before_pool;
    pool.jobs[1].native_pending=true;
    assert(!c3_radio_group_cancel_unpublished(&group,&pool,token,true));pool=before_pool;
    group.blocked=true;
    assert(!c3_radio_group_cancel_unpublished(&group,&pool,token,true));group=before_group;
    assert(c3_radio_jobs_publication_begin(&pool,token));
    assert(!c3_radio_group_cancel_unpublished(&group,&pool,token,true));
    assert(pool.jobs[1].state==C3_RADIO_JOB_PUBLISHING && pool.jobs[1].native_pending);
    assert(c3_radio_jobs_publication_confirm(&pool,token,
        (c3_radio_queue_snapshot_t){0,0},(c3_radio_queue_snapshot_t){1,1}));
    assert(!c3_radio_group_cancel_unpublished(&group,&pool,token,true));
    pool=before_pool;group=before_group;
    assert(c3_radio_group_cancel_unpublished(&group,&pool,token,true));
    assert(!pool.jobs[1].native_pending && pool.jobs[1].state==C3_RADIO_JOB_DONE);
    assert(!c3_radio_group_cancel_unpublished(&group,&pool,token,true));
    assert(!c3_radio_group_can_release(&group,&pool));
    publish(&pool,0u,0u);finish(&pool,&group,0u);
    assert(c3_radio_group_can_release(&group,&pool));
    assert(c3_radio_group_released(&group,&pool,true));
    assert(!c3_radio_group_cancel_unpublished(&group,&pool,token,true));
#if C3_CIS_RE_DUAL_BIS_RECOVERY
    /* First-eligible bootstrap: two unpublished prefix jobs are terminal,
     * but neither pool nor reservation is reusable until every tail retires. */
    pool=(c3_radio_jobs_t){0};group=(c3_radio_group_t){0};
    c3_radio_job_spec_t seven[7];
    for(unsigned i=0;i<7u;++i)seven[i]=(c3_radio_job_spec_t){
        .coarse=100u+4u*i,.fine=0,.activity=i+1u,.subevent=i,.channel=i,
        .bis_counter=7,.payload_count=7,.payload_count_valid=true,
        .bis_index=i<6u?i/3u+1u:0u,.copy_index=i<6u?i%3u:0u};
    assert(c3_radio_jobs_prepare_mapped(&pool,seven,7,0xfe));
    assert(c3_radio_group_begin(&group,&pool));
    assert(c3_radio_group_acquire(&group,true));
    for(unsigned i=0;i<2u;++i) {
        assert(c3_radio_group_cancel_unpublished(&group,&pool,group.token[i],true));
        assert(!c3_radio_group_can_release(&group,&pool));
    }
    assert(group.eof_mask==3u && group.retired_mask==3u);
    for(unsigned i=2;i<7u;++i) {publish(&pool,i,i);finish(&pool,&group,i);}
    assert(group.eof_mask==127u && group.retired_mask==127u);
    assert(c3_radio_group_can_release(&group,&pool));
    assert(c3_radio_group_released(&group,&pool,true));
#endif
    puts("radio group ownership tests passed");
}
