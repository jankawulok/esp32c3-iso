#include "c3_radio_group.h"
#ifdef ESP_PLATFORM
#include "esp_attr.h"
#define GROUP_IRAM IRAM_ATTR
#else
#define GROUP_IRAM
#endif

static int GROUP_IRAM index_of(const c3_radio_group_t *group, uint32_t token)
{
    if (!group || !group->prepared || !token) return -1;
    for (unsigned i=0;i<group->count && i<C3_RADIO_JOB_CAPACITY;++i)
        if (group->token[i]==token) return (int)i;
    return -1;
}

static bool GROUP_IRAM begin_layout(c3_radio_group_t *group,
                                      const c3_radio_jobs_t *pool, unsigned stride)
{
    if (!group || !pool || group->prepared || group->reservation_owned ||
        group->blocked || pool->rx_owner_token ||
        (pool->active_count<2u || pool->active_count>C3_RADIO_JOB_CAPACITY)) return false;
    for (unsigned i = 0; i < pool->active_count; ++i)
        if (!pool->jobs[i].token || pool->jobs[i].native_pending ||
            pool->jobs[i].state != C3_RADIO_JOB_PREPARED) return false;
    for (unsigned i=0;i<pool->active_count;++i) {
        unsigned subevent=stride*i;
        if (pool->jobs[i].spec.subevent!=subevent ||
            pool->jobs[i].spec.bis_counter!=pool->jobs[0].spec.bis_counter) return false;
        for (unsigned j=0;j<i;++j)
            if (pool->jobs[i].spec.activity==pool->jobs[j].spec.activity) return false;
    }
    group->count=pool->active_count;
    for (unsigned i=0;i<group->count;++i) group->token[i]=pool->jobs[i].token;
    group->eof_mask = 0u;
    group->retired_mask = 0u;
    group->prepared = true;
    return true;
}

bool GROUP_IRAM c3_radio_group_begin(c3_radio_group_t *group, const c3_radio_jobs_t *pool)
{
    return begin_layout(group,pool,pool && pool->active_count==2u?2u:1u);
}
bool GROUP_IRAM c3_radio_group_begin_adjacent(c3_radio_group_t *group, const c3_radio_jobs_t *pool)
{
    return pool && pool->active_count==2u && begin_layout(group,pool,1u);
}

bool GROUP_IRAM c3_radio_group_acquire(c3_radio_group_t *group, bool matches)
{
    if (!group || !group->prepared || group->blocked ||
        group->reservation_owned || !matches) return false;
    group->reservation_owned = true;
    return true;
}

bool GROUP_IRAM c3_radio_group_eof(c3_radio_group_t *group, c3_radio_jobs_t *pool,
                                   uint32_t token, uint32_t raw_status)
{
    int i = index_of(group, token);
    if (i < 0 || !pool || group->blocked || !group->reservation_owned ||
        (group->eof_mask & (1u << i))) return false;
    if (raw_status > 1u) { group->blocked = true; return false; }
    if (!c3_radio_jobs_released(pool, token, true)) {
        group->blocked = true;
        return false;
    }
    /* The per-job completion does not authorize removing the reservation. */
    group->eof_mask |= (uint8_t)(1u << i);
    return true;
}

bool GROUP_IRAM c3_radio_group_skipped(c3_radio_group_t *group, c3_radio_jobs_t *pool,
                                        uint32_t token, uint32_t raw_status)
{
    int i=index_of(group,token);
    if(i<0 || !pool || raw_status!=4u || group->blocked || !group->reservation_owned ||
       (group->eof_mask & (1u<<i)) || !c3_radio_jobs_released(pool,token,true)) return false;
    /* Terminal mask includes observed SKIP; native_pending is retained until
     * the backend supplies a separately verified queue-clear receipt. */
    group->eof_mask |= (uint8_t)(1u<<i);
    return true;
}

bool GROUP_IRAM c3_radio_group_retire(c3_radio_group_t *group, c3_radio_jobs_t *pool,
                                      uint32_t token, bool confirmed)
{
    int i = index_of(group, token);
    if (i < 0 || !pool || group->blocked || !group->reservation_owned ||
        !(group->eof_mask & (1u << i)) || (group->retired_mask & (1u << i)))
        return false;
    if (!c3_radio_jobs_native_retired(pool, token, confirmed)) {
        group->blocked = true;
        return false;
    }
    group->retired_mask |= (uint8_t)(1u << i);
    return true;
}

static bool GROUP_IRAM all_retired(const c3_radio_group_t *group,
                                     const c3_radio_jobs_t *pool)
{
    if (!group || !pool || group->blocked ||
        (group->count<2u || group->count>C3_RADIO_JOB_CAPACITY) ||
        pool->active_count!=group->count ||
        group->eof_mask != (1u<<group->count)-1u ||
        group->retired_mask != (1u<<group->count)-1u ||
        !c3_radio_jobs_reusable(pool)) return false;
    for (unsigned i = 0; i < group->count; ++i)
        if (pool->jobs[i].token != group->token[i] ||
            pool->jobs[i].state != C3_RADIO_JOB_DONE) return false;
    return true;
}

bool GROUP_IRAM c3_radio_group_can_release(const c3_radio_group_t *group,
                                           const c3_radio_jobs_t *pool)
{
    return group && group->prepared && group->reservation_owned && all_retired(group,pool);
}

bool GROUP_IRAM c3_radio_group_stop_retired(const c3_radio_group_t *group,
    const c3_radio_jobs_t *pool,bool dispatch_cleared,bool not_requeued)
{
    return group && !group->prepared && !group->reservation_owned &&
        dispatch_cleared && not_requeued && all_retired(group,pool);
}

bool GROUP_IRAM c3_radio_group_released(c3_radio_group_t *group,
                                        const c3_radio_jobs_t *pool, bool cleared)
{
    if (!c3_radio_group_can_release(group, pool)) return false;
    if (!cleared) { group->blocked = true; return false; }
    group->reservation_owned = false;
    group->prepared = false;
    return true;
}

bool GROUP_IRAM c3_radio_group_cancel_unpublished(c3_radio_group_t *group,
    c3_radio_jobs_t *pool,uint32_t token,bool reservation_removed)
{
    int i=index_of(group,token);
    if(i<0 || !pool || !reservation_removed || group->blocked ||
       !group->reservation_owned || pool->active_count!=group->count ||
       pool->jobs[i].token!=token || pool->jobs[i].native_pending ||
       pool->rx_owner_token==token || pool->jobs[i].state!=C3_RADIO_JOB_PREPARED ||
       ((group->eof_mask|group->retired_mask)&(1u<<i)))return false;
    if(!c3_radio_jobs_discard_prepared(pool,token))return false;
    /* Both masks are terminal accounting for this never-published job. They
     * do not authorize release until every other exact generation retires. */
    group->eof_mask|=(uint8_t)(1u<<i);
    group->retired_mask|=(uint8_t)(1u<<i);
    return true;
}

uint8_t GROUP_IRAM c3_radio_group_cancel_candidates(const c3_radio_group_t *g,
    const c3_radio_jobs_t *p,uint32_t source_token)
{
    int source=index_of(g,source_token);
    if(source<0 || !p || g->blocked || !g->reservation_owned ||
       p->active_count!=g->count || p->jobs[source].token!=source_token)return 0u;
    const c3_radio_job_t *a=&p->jobs[source];
    if(!a->spec.bis_index || a->spec.bis_index>2u || a->spec.copy_index>2u ||
       !a->spec.payload_count_valid || (a->state!=C3_RADIO_JOB_QUEUED &&
       a->state!=C3_RADIO_JOB_FINISHING && a->state!=C3_RADIO_JOB_DONE))return 0u;
    uint8_t mask=0u;
    for(unsigned i=0;i<g->count;i++) {
        const c3_radio_job_t *b=&p->jobs[i];
        if(b->token==g->token[i] && b->state==C3_RADIO_JOB_PREPARED && !b->native_pending &&
           p->rx_owner_token!=b->token && b->spec.bis_index==a->spec.bis_index &&
           b->spec.copy_index>a->spec.copy_index && b->spec.copy_index<=2u &&
           b->spec.payload_count_valid && b->spec.payload_count==a->spec.payload_count &&
           b->spec.bis_counter==a->spec.bis_counter &&
           !((g->eof_mask|g->retired_mask)&(1u<<i)))mask|=(uint8_t)(1u<<i);
    }
    return mask;
}
