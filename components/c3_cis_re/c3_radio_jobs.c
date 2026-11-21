#include "c3_radio_jobs.h"
#ifdef ESP_PLATFORM
#include "esp_attr.h"
#define JOB_IRAM IRAM_ATTR
#else
#define JOB_IRAM
#endif

bool JOB_IRAM c3_radio_jobs_backing_available(const c3_radio_job_spec_t *specs,
                                              unsigned count, const uint32_t busy[8])
{
    for (unsigned i = 0; i < count; ++i) {
        uint8_t activity = specs[i].activity;
        if (busy[activity >> 5] & (UINT32_C(1) << (activity & 31u))) {
            return false;
        }
    }
    return true;
}

static c3_radio_job_t *JOB_IRAM find_job(c3_radio_jobs_t *pool, uint32_t token)
{
    if (!pool || !token) return 0;
    unsigned index=token & C3_RADIO_TOKEN_MASK;
    if (index>=pool->active_count || index>=C3_RADIO_JOB_CAPACITY) return 0;
    c3_radio_job_t *job = &pool->jobs[index];
    return job->token == token ? job : 0;
}

static bool JOB_IRAM prepare_layout(c3_radio_jobs_t *pool,
                                       const c3_radio_job_spec_t *specs, unsigned count, unsigned stride, uint16_t available)
{
    if (!pool || pool->rx_owner_token || !specs || (count<2u || count>C3_RADIO_JOB_CAPACITY) ||
        !available || (available & ~UINT16_C(0x03fe))) return false;
    for (unsigned i=0;i<C3_RADIO_JOB_CAPACITY;++i) {
        c3_radio_job_state_t state=pool->jobs[i].state;
        if (pool->jobs[i].native_pending ||
            (state!=C3_RADIO_JOB_FREE && state!=C3_RADIO_JOB_DONE)) return false;
    }
    for (unsigned i=0;i<count;++i) {
        unsigned subevent=stride*i;
        if (specs[i].payload_count_valid!=specs[0].payload_count_valid ||
            (specs[i].payload_count_valid &&
             (specs[i].payload_count>=(UINT64_C(1)<<39) ||
              (uint16_t)specs[i].payload_count!=specs[i].bis_counter ||
              specs[i].payload_count!=specs[0].payload_count)) ||
            specs[i].bis_counter!=specs[0].bis_counter || specs[i].subevent!=subevent ||
            specs[i].activity<1u || specs[i].activity>=10u ||
            !(available & (UINT16_C(1)<<specs[i].activity)) ||
            specs[i].coarse>0x0fffffffu || specs[i].fine>=625u || specs[i].channel>36u || specs[i].bis_index>31u || specs[i].copy_index>2u)
            return false;
        for (unsigned j=0;j<i;++j)
            if (specs[i].activity==specs[j].activity) return false;
    }
    /* Validate every slot before changing any. Two token bits encode 0..3;
     * indices beyond the active count are invalid and generation0 is never published. */
    pool->generation=(pool->generation+1u)&(UINT32_MAX>>C3_RADIO_TOKEN_BITS);
    if (!pool->generation) pool->generation=1u;
    pool->active_count=(uint8_t)count;
    for (unsigned i=0;i<C3_RADIO_JOB_CAPACITY;++i) {
        pool->jobs[i]=(c3_radio_job_t){0};
        if (i<count) {
            pool->jobs[i].spec=specs[i];
            pool->jobs[i].token=(pool->generation<<C3_RADIO_TOKEN_BITS)|i;
            pool->jobs[i].state=C3_RADIO_JOB_PREPARED;
        }
    }
    return true;
}

bool JOB_IRAM c3_radio_jobs_prepare_set(c3_radio_jobs_t *pool,
                                      const c3_radio_job_spec_t *specs, unsigned count)
{
    if(count<2u || count>C3_RADIO_JOB_CAPACITY)return false;
    return prepare_layout(pool,specs,count,count==2u?2u:1u,
                          (uint16_t)((1u<<(count+1u))-2u));
}

bool JOB_IRAM c3_radio_jobs_prepare_mapped(c3_radio_jobs_t *pool,
    const c3_radio_job_spec_t *specs,unsigned count,uint16_t available_activity_mask)
{
    return prepare_layout(pool,specs,count,count==2u?2u:1u,available_activity_mask);
}
bool JOB_IRAM c3_radio_jobs_prepare_adjacent(c3_radio_jobs_t *pool,
                                           const c3_radio_job_spec_t specs[2])
{
    return prepare_layout(pool,specs,2u,1u,UINT16_C(6));
}

bool JOB_IRAM c3_radio_jobs_prepare(c3_radio_jobs_t *pool,
                                   const c3_radio_job_spec_t specs[C3_RADIO_JOB_COUNT])
{
    return c3_radio_jobs_prepare_set(pool,specs,C3_RADIO_JOB_COUNT);
}

bool JOB_IRAM c3_radio_jobs_queued(c3_radio_jobs_t *pool, uint32_t token)
{
    c3_radio_job_t *job = find_job(pool, token);
    if (!job || job->state != C3_RADIO_JOB_PREPARED) return false;
    job->state = C3_RADIO_JOB_QUEUED;
    job->native_pending = true;
    return true;
}

bool JOB_IRAM c3_radio_jobs_publication_begin(c3_radio_jobs_t *pool, uint32_t token)
{
    c3_radio_job_t *job = find_job(pool, token);
    if (!job || job->state != C3_RADIO_JOB_PREPARED) return false;
    job->state = C3_RADIO_JOB_PUBLISHING;
    job->native_pending = true;
    return true;
}

bool JOB_IRAM c3_radio_jobs_publication_confirm(c3_radio_jobs_t *pool, uint32_t token,
                                              c3_radio_queue_snapshot_t before,
                                              c3_radio_queue_snapshot_t after)
{
    c3_radio_job_t *job = find_job(pool, token);
    if (!job || job->state != C3_RADIO_JOB_PUBLISHING ||
        before.producer >= 16u || after.producer >= 16u ||
        after.producer != ((before.producer + 1u) & 15u) ||
        after.outstanding != (uint8_t)(before.outstanding + 1u)) return false;
    job->state = C3_RADIO_JOB_QUEUED;
    return true;
}

bool JOB_IRAM c3_radio_jobs_discard_prepared(c3_radio_jobs_t *pool, uint32_t token)
{
    c3_radio_job_t *job = find_job(pool, token);
    if (!job || job->state != C3_RADIO_JOB_PREPARED) return false;
    job->state = C3_RADIO_JOB_DONE;
    return true;
}

bool JOB_IRAM c3_radio_jobs_frame(c3_radio_jobs_t *pool, uint32_t token,
                                  uint32_t status, c3_radio_job_action_t *action)
{
    if (!action) return false;
    *action = (c3_radio_job_action_t){0};
    c3_radio_job_t *job = find_job(pool, token);
    if (!job || job->state != C3_RADIO_JOB_QUEUED ||
        (status != 0u && status != 1u && status != 2u && status != 4u)) {
        if (pool) ++pool->rejected_callbacks;
        return false;
    }
    action->token = token;
    action->activity = job->spec.activity;
    action->subevent = job->spec.subevent;
    action->bis_index = job->spec.bis_index;
    action->raw_status = (uint8_t)status;
    action->poll_rx = status != 4u;
    action->finish = status != 2u;
    if (action->finish) job->state = C3_RADIO_JOB_FINISHING;
    return true;
}

bool JOB_IRAM c3_radio_jobs_released(c3_radio_jobs_t *pool, uint32_t token,
                                    bool native_release_confirmed)
{
    c3_radio_job_t *job = find_job(pool, token);
    if (!job || job->state != C3_RADIO_JOB_FINISHING ||
        !native_release_confirmed || pool->rx_owner_token == token) return false;
    job->state = C3_RADIO_JOB_DONE;
    return true;
}

bool JOB_IRAM c3_radio_jobs_rx_claim(c3_radio_jobs_t *pool, uint32_t token,
                                     uint8_t cursor, uint8_t activity)
{
    c3_radio_job_t *job = find_job(pool, token);
    if (!job || pool->rx_owner_token || cursor >= 10u ||
        job->spec.activity != activity ||
        (job->state != C3_RADIO_JOB_QUEUED &&
         job->state != C3_RADIO_JOB_FINISHING)) return false;
    pool->rx_cursor = cursor;
    pool->rx_owner_token = token;
    return true;
}

bool JOB_IRAM c3_radio_jobs_native_retired(c3_radio_jobs_t *pool, uint32_t token,
                                         bool confirmed)
{
    c3_radio_job_t *job = find_job(pool, token);
    if (!job || !confirmed || !job->native_pending ||
        job->state != C3_RADIO_JOB_DONE || pool->rx_owner_token == token) return false;
    job->native_pending = false;
    return true;
}

bool JOB_IRAM c3_radio_jobs_reusable(const c3_radio_jobs_t *pool)
{
    if (!pool || pool->rx_owner_token) return false;
    for (unsigned i = 0; i < C3_RADIO_JOB_CAPACITY; ++i)
        if (pool->jobs[i].native_pending ||
            (pool->jobs[i].state != C3_RADIO_JOB_FREE &&
             pool->jobs[i].state != C3_RADIO_JOB_DONE)) return false;
    return true;
}

bool JOB_IRAM c3_radio_jobs_rx_free_owned(const c3_radio_jobs_t *pool,uint32_t token,
    uint32_t callback_token,bool in_callback,uint8_t cursor)
{
    if(!pool || !in_callback || !token || callback_token!=token ||
       pool->rx_owner_token!=token || cursor>=10u || pool->rx_cursor!=cursor ||
       (token&C3_RADIO_TOKEN_MASK)>=pool->active_count)return false;
    const c3_radio_job_t *job=&pool->jobs[token&C3_RADIO_TOKEN_MASK];
    return job->token==token && job->native_pending &&
        (job->state==C3_RADIO_JOB_QUEUED || job->state==C3_RADIO_JOB_FINISHING);
}

bool JOB_IRAM c3_radio_jobs_rx_retired(c3_radio_jobs_t *pool, uint32_t token,
                                       uint8_t observed_cursor)
{
    if (!pool || !token || pool->rx_owner_token != token) return false;
    uint8_t expected = pool->rx_cursor == 9u ? 0u : pool->rx_cursor + 1u;
    if (observed_cursor != expected) return false;
    pool->rx_owner_token = 0;
    return true;
}

static void put_word(uint8_t *bytes, uint32_t value)
{
    for (unsigned i = 0; i < 4u; ++i) bytes[i] = (uint8_t)(value >> (8u * i));
}

bool c3_radio_jobs_program_image(c3_radio_jobs_t *pool, uint32_t token,
                                 uint32_t callback_word, uint32_t duration_hus,
                                 uint8_t priority,
                                 uint8_t image[C3_RADIO_PROGRAM_BYTES])
{
    c3_radio_job_t *job = find_job(pool, token);
    if (!image || !job || job->state != C3_RADIO_JOB_PREPARED ||
        !callback_word || !duration_hus || duration_hus >= 0x8000u ||
        priority > 31u) return false;
    for (unsigned i = 0; i < C3_RADIO_PROGRAM_BYTES; ++i) image[i] = 0;
    put_word(image, callback_word);
    put_word(image + 4, job->spec.coarse);
    put_word(image + 8, job->spec.fine);
    put_word(image + 12, duration_hus);
    put_word(image + 16, job->token);
    image[20] = priority;
    image[23] = 15u;
    image[24] = job->spec.activity;
    image[26] = 1u;
    return true;
}

bool c3_radio_jobs_prepare_pair(c3_radio_jobs_t *pool,
                                const c3_radio_job_spec_t *first,
                                uint32_t spacing_hus, uint8_t third_channel,
                                uint32_t callback_word, uint32_t duration_hus,
                                uint8_t priority,
                                uint8_t images[C3_RADIO_JOB_COUNT][C3_RADIO_PROGRAM_BYTES])
{
    if (!pool || !first || !images || !callback_word || priority > 31u ||
        !duration_hus || duration_hus >= 0x8000u ||
        spacing_hus < duration_hus || spacing_hus > 20000u ||
        duration_hus > 20000u - spacing_hus ||
        first->coarse > 0x0fffffffu || first->fine >= 625u ||
        first->subevent != 0u || first->activity < 1u || first->activity > 2u ||
        first->channel > 36u || third_channel > 36u) return false;

    c3_radio_job_spec_t specs[C3_RADIO_JOB_COUNT] = {*first, *first};
    specs[1].coarse = (first->coarse + spacing_hus / 625u) & 0x0fffffffu;
    specs[1].fine += spacing_hus % 625u;
    if (specs[1].fine >= 625u) {
        specs[1].fine -= 625u;
        specs[1].coarse = (specs[1].coarse + 1u) & 0x0fffffffu;
    }
    specs[1].activity = (uint8_t)(3u - first->activity);
    specs[1].subevent = 2u;
    specs[1].channel = third_channel;

    c3_radio_jobs_t prepared = *pool;
    uint8_t staged[C3_RADIO_JOB_COUNT][C3_RADIO_PROGRAM_BYTES];
    if (!c3_radio_jobs_prepare(&prepared, specs)) return false;
    for (unsigned i = 0; i < C3_RADIO_JOB_COUNT; ++i)
        if (!c3_radio_jobs_program_image(&prepared, prepared.jobs[i].token,
                                         callback_word, duration_hus, priority,
                                         staged[i])) return false;
    *pool = prepared;
    for (unsigned i = 0; i < C3_RADIO_JOB_COUNT; ++i)
        for (unsigned j = 0; j < C3_RADIO_PROGRAM_BYTES; ++j)
            images[i][j] = staged[i][j];
    return true;
}

bool c3_radio_jobs_prepare_triple(c3_radio_jobs_t *pool,
    const c3_radio_job_spec_t *first, uint32_t spacing,
    const uint8_t channels[3], uint32_t callback, uint32_t duration,
    uint8_t priority, uint8_t images[3][C3_RADIO_PROGRAM_BYTES])
{
    if (!pool || !first || !channels || !images || !callback || priority>31u ||
        !duration || duration>=0x8000u || spacing<duration || spacing>10000u ||
        duration>20000u-2u*spacing || first->activity!=1u || first->subevent!=0u ||
        first->channel!=channels[0] || first->coarse>0x0fffffffu || first->fine>=625u)
        return false;
    c3_radio_job_spec_t specs[3];
    for (unsigned i=0;i<3u;++i) {
        specs[i]=*first;
        uint32_t offset=i*spacing;
        specs[i].coarse=(first->coarse+offset/625u)&0x0fffffffu;
        specs[i].fine=first->fine+offset%625u;
        if (specs[i].fine>=625u) {
            specs[i].fine-=625u;
            specs[i].coarse=(specs[i].coarse+1u)&0x0fffffffu;
        }
        specs[i].activity=(uint8_t)(i+1u);
        specs[i].subevent=(uint8_t)i;
        specs[i].channel=channels[i];
    }
    c3_radio_jobs_t staged=*pool;
    uint8_t staged_images[3][C3_RADIO_PROGRAM_BYTES];
    if (!c3_radio_jobs_prepare_set(&staged,specs,3u)) return false;
    for (unsigned i=0;i<3u;++i)
        if (!c3_radio_jobs_program_image(&staged,staged.jobs[i].token,callback,duration,
                                         priority,staged_images[i])) return false;
    *pool=staged;
    for (unsigned i=0;i<3u;++i)
        for (unsigned j=0;j<C3_RADIO_PROGRAM_BYTES;++j) images[i][j]=staged_images[i][j];
    return true;
}

uint8_t JOB_IRAM c3_radio_jobs_dual_activity(unsigned base,unsigned job)
{
    if(job>=7u || (base!=1u && base!=2u && base!=3u))return 0;
    if(base==1u)return (uint8_t)(job+1u);
    if(base==3u)return (uint8_t)(job==0u?1u:job+2u);
    return (uint8_t)(job==2u?8u:job>2u?job+1u:job+2u);
}

bool JOB_IRAM c3_radio_jobs_head_owned(const c3_radio_jobs_t *pool,
    const c3_radio_head_observation_t *head, uint32_t event, uint32_t token)
{
    if(!pool || !head || !event || !head->owner ||
       head->owner!=head->environment || head->active!=head->owner ||
       head->consumer>=16u || !head->outstanding || head->outstanding>16u ||
       !head->valid || !head->expected_callback ||
       head->callback!=head->expected_callback || !head->token ||
       (token && token!=head->token) || head->event!=event ||
       !pool->active_count || pool->active_count>C3_RADIO_JOB_CAPACITY ||
       (head->token&C3_RADIO_TOKEN_MASK)>=pool->active_count)return false;
    const c3_radio_job_t *job=&pool->jobs[head->token&C3_RADIO_TOKEN_MASK];
    return job->token==head->token && job->state==C3_RADIO_JOB_QUEUED &&
        job->native_pending;
}
