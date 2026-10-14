#include "c3_radio_jobs.h"
#include <assert.h>
#include <stdio.h>

static void prepare(c3_radio_jobs_t *pool, uint8_t images[2][C3_RADIO_PROGRAM_BYTES])
{
    c3_radio_job_spec_t first = {
        .coarse=100, .fine=500, .bis_counter=42,
        .activity=1, .subevent=0, .channel=12
    };
    assert(c3_radio_jobs_prepare_pair(pool, &first, 3256, 25,
                                     0x40380000u, 3000, 5, images));
}

int main(void)
{
    c3_radio_jobs_t pool = {0};
    uint8_t images[2][C3_RADIO_PROGRAM_BYTES];
    prepare(&pool, images);
    uint32_t first = pool.jobs[0].token, third = pool.jobs[1].token;
    c3_radio_queue_snapshot_t before = {.producer=15, .outstanding=0};
    c3_radio_queue_snapshot_t after = {.producer=0, .outstanding=1};
    assert(!c3_radio_jobs_publication_confirm(&pool, first, before, after));
    assert(c3_radio_jobs_publication_begin(&pool, first));
    assert(!c3_radio_jobs_discard_prepared(&pool, first));
    /* Advancing only one field does not establish native acceptance. */
    c3_radio_queue_snapshot_t incomplete = {.producer=0, .outstanding=0};
    assert(!c3_radio_jobs_publication_confirm(&pool, first, before, incomplete));
    assert(pool.jobs[0].state == C3_RADIO_JOB_PUBLISHING);
    assert(!c3_radio_jobs_queued(&pool, first));
    assert(c3_radio_jobs_publication_confirm(&pool, first, before, after));
    assert(!c3_radio_jobs_publication_confirm(&pool, first, before, after));
    /* A second native call has ambiguous evidence; neither job can be reused. */
    assert(c3_radio_jobs_publication_begin(&pool, third));
    c3_radio_queue_snapshot_t second = {.producer=1, .outstanding=2};
    assert(!c3_radio_jobs_publication_confirm(&pool, third, after, after));
    assert(!c3_radio_jobs_discard_prepared(&pool, third));
    c3_radio_job_action_t action;
    assert(!c3_radio_jobs_frame(&pool, third, 0, &action));
    assert(c3_radio_jobs_frame(&pool, first, 0, &action));
    assert(c3_radio_jobs_released(&pool, first, true));
    assert(c3_radio_jobs_native_retired(&pool, first, true));
    assert(pool.jobs[1].state == C3_RADIO_JOB_PUBLISHING);
    assert(!c3_radio_jobs_prepare_pair(&pool, &pool.jobs[0].spec, 3256, 25,
                                      0x40380000u, 3000, 5, images));
    assert(!c3_radio_jobs_publication_confirm(&pool, third,
        (c3_radio_queue_snapshot_t){.producer=16, .outstanding=1}, second));
    assert(!c3_radio_jobs_publication_confirm(&pool, third, after,
        (c3_radio_queue_snapshot_t){.producer=2, .outstanding=2}));
    assert(c3_radio_jobs_publication_confirm(&pool, third, after, second));
    assert(c3_radio_jobs_frame(&pool, third, 4, &action));
    assert(c3_radio_jobs_released(&pool, third, true));
    assert(c3_radio_jobs_native_retired(&pool, third, true));
    prepare(&pool, images);
    assert(!c3_radio_jobs_publication_begin(&pool, first));
    /* No second native call: discard that PREPARED job, retain accepted first. */
    first = pool.jobs[0].token;
    third = pool.jobs[1].token;
    assert(c3_radio_jobs_publication_begin(&pool, first));
    assert(c3_radio_jobs_publication_confirm(&pool, first, before, after));
    assert(c3_radio_jobs_discard_prepared(&pool, third));
    assert(!c3_radio_jobs_discard_prepared(&pool, first));
    assert(c3_radio_jobs_frame(&pool, first, 0, &action));
    assert(c3_radio_jobs_released(&pool, first, true));
    assert(c3_radio_jobs_native_retired(&pool, first, true));
    prepare(&pool, images);
    puts("radio publication/partial acceptance tests PASS");
    return 0;
}
